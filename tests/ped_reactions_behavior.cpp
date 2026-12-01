// Behaviour of the ped reactions port (PedDecision.h, PedReactions.h, PedFall.h) on synthetic
// clips and a flat floor: the decision maker files, the events a shot, an aimed gun and an
// approaching vehicle add, the responses and the tasks they start. With a fixture from
// tools/prepare_ped_events_oracle.py the pure parts are compared with gta_sa.exe 1.0 US.
#include "GameLogic.h"
#include "PedCheats.h"
#include "PedCombat.h"
#include "PedFall.h"
#include "PedReactions.h"
#include "ExeTablesForTests.h"

#include <bit>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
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

float F(std::istream& in) {
    std::string token;
    in >> token;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

sa::Vector3 V(std::istream& in) {
    const float x = F(in), y = F(in), z = F(in);
    return {x, y, z};
}

std::uint32_t Bits(float value) {
    return std::bit_cast<std::uint32_t>(value);
}

// How many numbers a generator started from seed has given out.
int RandsTaken(std::uint32_t seed, sa::CrtRandom after) {
    for (int taken = 0; taken < 16; ++taken) {
        sa::CrtRandom probe(seed);
        for (int i = 0; i < taken; ++i) {
            probe.Next();
        }
        sa::CrtRandom copy = after;
        if (probe.Next() == copy.Next() && probe.Next() == copy.Next() && probe.Next() == copy.Next()) {
            return taken;
        }
    }
    return -1;
}

// --- The comparison with the executable ---------------------------------------------------

int Compare(const char* path) {
    std::ifstream fixture(path);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    // The table of the "makers" lines: every decision names its slot.
    sa::PedDecisionMakers table;
    const auto fill = [](sa::PedDecisionMaker& maker, int number) {
        for (std::size_t index = 0; index < sa::PedDecisionMaker::kDecisions; ++index) {
            sa::PedDecision& d = maker.decisions[index];
            d.tasks[0] = number * 41 + static_cast<int>(index);
            d.probabilities[0] = {100, 100, 100, 100};
            d.allowed[0] = {true, true};
        }
    };
    for (int maker = 0; maker < 20; ++maker) {
        fill(table.makers[static_cast<std::size_t>(maker)], maker);
    }
    fill(table.defaultRandom, 20);
    fill(table.defaultMission, 21);
    fill(table.defaultPlayer, 22);
    for (int event = 0; event < sa::ped_event::Total; ++event) {
        table.eventIndices[static_cast<std::size_t>(event)] = (event * 7) % 41;
    }
    int cases = 0, failed = 0;
    int decisions = 0, makers = 0, headings = 0, seeing = 0, danger = 0, events = 0, runOver = 0, responses = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        bool same = true;
        std::ostringstream detail;
        if (kind == "decision") {
            int source = 0, vehicle = 0, avoid1 = 0, avoid2 = 0, avoid3 = 0, seek = 0;
            std::uint32_t seed = 0;
            in >> source >> vehicle >> avoid1 >> avoid2 >> avoid3 >> seek >> seed;
            sa::PedDecision d;
            for (auto& task : d.tasks) {
                in >> task;
            }
            for (auto& choice : d.probabilities) {
                for (auto& probability : choice) {
                    int value = 0;
                    in >> value;
                    probability = static_cast<std::uint8_t>(value);
                }
            }
            for (auto& choice : d.allowed) {
                for (auto& flag : choice) {
                    int value = 0;
                    in >> value;
                    flag = value != 0;
                }
            }
            int task = 0, rands = 0;
            in >> separator >> task >> rands;
            sa::CrtRandom random(seed);
            const int got = sa::MakeDecision(d, static_cast<sa::PedEventSource>(source), vehicle != 0, avoid1, avoid2,
                                             avoid3, seek, random);
            const int taken = RandsTaken(seed, random);
            same = got == task && taken == rands;
            detail << "task " << got << " / " << task << ", rands " << taken << " / " << rands;
            ++decisions;
        } else if (kind == "makers") {
            int maker = 0, mission = 0, event = 0, task = 0;
            in >> maker >> mission >> event >> separator >> task;
            sa::CrtRandom random(1);
            const int got = table.MakeDecision(maker, mission != 0, event, sa::PedEventSource::Neutral, false, -1, -1, -1,
                                               -1, random);
            same = got == task;
            detail << "task " << got << " / " << task;
            ++makers;
        } else if (kind == "heading") {
            const float x = F(in), y = F(in);
            int direction = 0;
            in >> separator >> direction;
            const int got = sa::NodeHeadingFromVector(x, y);
            same = got == direction;
            detail << "direction " << got << " / " << direction;
            ++headings;
        } else if (kind == "seeing") {
            const sa::Vector3 position = V(in), forward = V(in);
            const float range = F(in);
            const sa::Vector3 point = V(in);
            int seen = 0;
            in >> separator >> seen;
            same = sa::IsInSeeingRange(position, forward, range, point) == (seen != 0);
            ++seeing;
        } else if (kind == "danger") {
            sa::PedThreatState vehicle;
            vehicle.matrix.right = V(in);
            vehicle.matrix.forward = V(in);
            vehicle.matrix.position = V(in);
            vehicle.moveSpeed = V(in);
            vehicle.boxMax.x = F(in);
            vehicle.boxMax.y = F(in);
            int type = 0, style = 0, status = 0, players = 0, horn = 0, driver = 0, usesCollision = 0;
            in >> type >> style >> status >> players >> horn >> driver;
            const sa::Vector3 ped = V(in);
            int hornEvent = 0, approach = 0, anger = 0;
            in >> usesCollision >> separator >> hornEvent >> approach >> anger;
            vehicle.vehicleType = type;
            vehicle.drivingStyle = static_cast<std::uint8_t>(style);
            vehicle.status = status;
            vehicle.isPlayersVehicle = players != 0;
            vehicle.hornCounter = static_cast<std::uint32_t>(horn);
            vehicle.hasDriver = driver != 0;
            vehicle.driverPedType = driver == 1 ? 0 : 4;
            const sa::PedDangerResult got = sa::ScanPedDanger(vehicle, ped, usesCollision != 0);
            same = got.horn == (hornEvent != 0) && got.approach == (approach != 0) && got.angerAtPlayer == (anger != 0);
            detail << "horn " << got.horn << " / " << hornEvent << ", approach " << got.approach << " / " << approach
                   << ", anger " << got.angerAtPlayer << " / " << anger;
            ++danger;
            events += hornEvent + approach;
        } else if (kind == "runover") {
            sa::PedThreatState vehicle;
            vehicle.matrix.right = V(in);
            vehicle.matrix.forward = V(in);
            vehicle.matrix.up = V(in);
            vehicle.matrix.position = V(in);
            vehicle.moveSpeed = V(in);
            vehicle.boxMin = V(in);
            vehicle.boxMax = V(in);
            int status = 0, horn = 0, createdBy = 0, pedType = 0, current = 0, setHeading = 0, rands = 0;
            in >> status >> horn;
            const sa::Vector3 ped = V(in), pedForward = V(in);
            std::uint32_t seed = 0;
            std::string names;
            in >> createdBy >> pedType >> current >> seed >> separator >> names;
            std::uint32_t values[3]{}, currentRotation = 0, aimingRotation = 0;
            in >> std::hex >> values[0] >> values[1] >> values[2] >> currentRotation >> aimingRotation >> std::dec >>
                setHeading >> rands;
            vehicle.status = status;
            vehicle.hornCounter = static_cast<std::uint32_t>(horn);
            sa::PedRunOverInputs inputs;
            inputs.pedPosition = ped;
            inputs.createdByMission = createdBy == 2;
            inputs.pedIsCop = pedType == 6;
            const float dx = vehicle.matrix.position.x - ped.x, dy = vehicle.matrix.position.y - ped.y,
                        dz = vehicle.matrix.position.z - ped.z;
            inputs.vehicleInFront = dy * pedForward.y + dz * pedForward.z + dx * pedForward.x > 0.0f;
            inputs.currentEventType = current == 0 ? -1 : current;
            sa::PedReactionEvent event;
            event.type = sa::ped_event::PotentialGetRunOver;
            event.source = {sa::PedThreat::Kind::Vehicle, 1};
            sa::CrtRandom random(seed);
            const sa::PedResponse r = sa::ComputeVehiclePotentialCollisionResponse(event, &vehicle, inputs, random);
            const int taken = RandsTaken(seed, random);
            std::string got = "none";
            std::uint32_t gotValues[3]{};
            using Kind = sa::PedResponse::Kind;
            const auto headingValues = [&] {
                gotValues[0] = Bits(r.heading);
                gotValues[1] = Bits(0.5f);
                gotValues[2] = Bits(0.2f);
            };
            switch (r.kind) {
            case Kind::EvasiveStep:
            case Kind::EvasiveDiveAndGetUp:
                got = r.kind == Kind::EvasiveStep ? "step" : "dive";
                gotValues[0] = Bits(r.direction.x);
                gotValues[1] = Bits(r.direction.y);
                gotValues[2] = Bits(r.direction.z);
                break;
            case Kind::HandsUp:
                got = "handsup";
                gotValues[0] = static_cast<std::uint32_t>(r.time);
                break;
            case Kind::ShakeFist:
                got = "fist";
                break;
            case Kind::FaceAndShakeFist:
                got = "sequence+heading+fist";
                headingValues();
                break;
            case Kind::AchieveHeading:
                got = "heading";
                headingValues();
                break;
            case Kind::NotPorted:
                got = "flee";
                gotValues[0] = static_cast<std::uint32_t>(r.time);
                break;
            default:
                break;
            }
            const std::uint32_t gotAiming = r.setAimingRotation ? Bits(r.heading) : 0;
            const std::uint32_t gotCurrent = r.setCurrentRotation ? Bits(r.heading) : 0;
            same = got == names && gotValues[0] == values[0] && gotValues[1] == values[1] && gotValues[2] == values[2] &&
                   gotAiming == aimingRotation && gotCurrent == currentRotation && (r.setCurrentRotation ? 1 : 0) == setHeading &&
                   taken == rands;
            detail << got << " / " << names << std::hex << ", values " << gotValues[0] << ' ' << gotValues[1] << ' '
                   << gotValues[2] << " / " << values[0] << ' ' << values[1] << ' ' << values[2] << ", rotations "
                   << gotCurrent << ' ' << gotAiming << " / " << currentRotation << ' ' << aimingRotation << std::dec
                   << ", rands " << taken << " / " << rands;
            ++runOver;
            responses += names != "none";
        } else {
            continue;
        }
        ++cases;
        if (!same && failed++ < 16) {
            std::cerr << "line " << cases << " (" << kind << "): " << detail.str() << '\n';
        }
    }
    std::cout << decisions << " decisions, " << makers << " decision maker lookups, " << headings << " node headings, "
              << seeing << " seeing range cases, " << danger << " danger scans (" << events << " events), " << runOver
              << " run-over responses (" << responses << " with a task): " << failed << " differ\n";
    return failed == 0 && decisions > 0 && danger > 0 && runOver > 0 ? 0 : 1;
}

// --- Behaviour ----------------------------------------------------------------------------

sa::AnimBlendHierarchy Clip(const std::string& name, float length) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.boneId = 0;
    root.hasTranslation = true;
    root.frames.push_back({{0, 0, 0, 1}, 0.0f, {0, 0, 0}});
    root.frames.push_back({{0, 0, 0, 1}, length, {0, 0, 0}});
    h.sequences.push_back(root);
    h.totalTime = length;
    return h;
}

sa::ColVertex Vertex(float x, float y, float z) {
    return {static_cast<std::int16_t>(std::lround(x * 128.0f)), static_cast<std::int16_t>(std::lround(y * 128.0f)),
            static_cast<std::int16_t>(std::lround(z * 128.0f))};
}

sa::ColModel Floor(float half) {
    sa::ColModel m;
    const sa::Vector3 corners[4] = {{-half, -half, 0}, {-half, half, 0}, {half, half, 0}, {half, -half, 0}};
    for (const auto& p : corners) {
        m.vertices.push_back(Vertex(p.x, p.y, p.z));
    }
    m.triangles.push_back({0, 1, 2, 0, 0});
    m.triangles.push_back({0, 2, 3, 0, 0});
    m.boxMin = {-half, -half, -0.1f};
    m.boxMax = {half, half, 0.1f};
    m.sphereRadius = half * 1.5f;
    return m;
}

// The rows of R_Norm.ped the reactions read (events 12, 15 and 31), in the file's format.
std::string DecisionText() {
    const std::string empty = "-1,0.0,0.0,0.0,0.0,0,0,0,0,0,0,0,0,";
    const auto choice = [](int task, int f, int t, int p, int n, int vehicle, int foot) {
        std::ostringstream out;
        out << task << ',' << f << ".000000," << t << ".000000," << p << ".000000," << n << ".000000," << vehicle << ','
            << foot << ",0,0,0,0,0,0,";
        return out.str();
    };
    std::string text = "data values2:\n";
    text += "12,4," + choice(603, 100, 100, 100, 100, 0, 1) + empty + empty + empty + empty + empty + "\n";
    text += "15,4," + choice(911, 5, 70, 50, 50, 0, 1) + choice(415, 0, 0, 0, 50, 0, 1) + choice(300, 0, 0, 20, 20, 0, 1) +
            choice(911, 95, 0, 0, 0, 0, 1) + choice(726, 0, 100, 100, 0, 1, 0) + choice(200, 0, 1000, 100, 0, 1, 0) + "\n";
    text += "31,4," + choice(601, 100, 100, 100, 100, 0, 1) + empty + empty + empty + empty + empty + "\n";
    return text;
}

const char* kPedEvents = "EVENT_DRAGGED_OUT_CAR 7 \n\nEVENT_DAMAGE 9 \n\nEVENT_POTENTIAL_GET_RUN_OVER 12 \n\n"
                         "EVENT_SHOT_FIRED 15 \n\nEVENT_GUN_AIMED_AT 31 \n";

// A civilian standing at the origin of a floor, facing +y, the player 5 m in front of it and
// a vehicle that may drive at it.
struct World {
    World() {
        world.AddBuilding({world.AddModel(Floor(200.0f)), sa::Matrix{}, true});
        physics = std::make_unique<sa::PedPhysicsWorld>(world, surfaces);
        std::vector<sa::AnimBlendHierarchy> clips;
        std::set<std::string> seen;
        for (const char* name : sa::StockAnimAssocDefinitions()[0].animNames) {
            std::string upper(name);
            for (char& c : upper) {
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
            if (*name && seen.insert(upper).second) {
                clips.push_back(Clip(name, 0.4f));
            }
        }
        anims.LoadAnimBlock("PED", std::move(clips));
        anims.CreateAnimAssocGroups();
        std::vector<sa::AnimBlendFrame> frames;
        for (const sa::PedBone& bone : sa::PedBones()) {
            sa::AnimBlendFrame frame;
            frame.boneId = bone.boneId;
            frames.push_back(frame);
        }
        clump.InitFrames(std::move(frames));
        sa::SetRotateZOnly(ped.matrix, 0.0f);
        ped.matrix.position = {0, 0, 1.0f};
        ped.pedType = 4;
        ped.status = 4;
        sa::PedJumpInputs inputs;
        inputs.hasPlayerData = false;
        context = std::make_unique<sa::PedJumpContext>(
            sa::PedJumpContext{ped, player, nullptr, clump, anims, *physics, inputs});
        std::string error;
        Check(decisions.LoadEventIndices(kPedEvents, &error), "PedEvent.txt loads: " + error);
        Check(decisions.LoadDefaults([](std::string_view name, std::string& text) {
            if (name != "R_Norm.ped") {
                return false;
            }
            text = DecisionText();
            return true;
        }, &error), "the decision makers load: " + error);
        reactions.decisions = &decisions;
        reactions.random = &random;
        reactions.threat = [this](const sa::PedThreat& threat, sa::PedThreatState& state) {
            if (threat.kind == sa::PedThreat::Kind::Ped && threat.id == 1 && playerExists) {
                state = {};
                state.matrix.position = playerPosition;
                state.pedType = 0;
                return true;
            }
            if (threat.kind == sa::PedThreat::Kind::Vehicle && threat.id == 2) {
                state = vehicle;
                return true;
            }
            return false;
        };
        context->reactions = &reactions;
        context->profile = &intelligence.reaction;
        intelligence.reaction.decisionMakerType = 2; // R_Norm
        vehicle.matrix.position = {0, 12.0f, 1.0f};
        vehicle.matrix.forward = {0, -1, 0};
        vehicle.matrix.right = {-1, 0, 0};
        vehicle.moveSpeed = {0, -0.4f, 0};
        vehicle.boxMin = {-1.0f, -2.4f, -0.7f};
        vehicle.boxMax = {1.0f, 2.4f, 0.8f};
        vehicle.isPlayersVehicle = true;
        vehicle.hasDriver = true;
        vehicle.driverPedType = 0;
        for (int i = 0; i < 10; ++i) {
            Frame();
        }
    }

    void Frame() {
        clump.Update(0.02f, true);
        sa::PedPhysicsFrameInput input;
        ms += 20;
        ++frame;
        input.timeInMilliseconds = ms;
        context->in.timeInMilliseconds = ms;
        context->in.frameCounter = frame;
        physics->ProcessFrame(ped, input, [&](sa::PedPhysicsState&, sa::PedPhysicsFrameInput&) {
            intelligence.Process(*context);
        });
    }

    sa::PedReactionEvent Shot() const {
        sa::PedReactionEvent e;
        e.type = sa::ped_event::ShotFired;
        e.source = {sa::PedThreat::Kind::Ped, 1};
        e.start = playerPosition;
        e.end = {playerPosition.x + 40.0f, playerPosition.y, playerPosition.z};
        return e;
    }

    std::vector<std::int32_t> Chain(const sa::PedJumpTask* task) const {
        return task ? task->State().chain : std::vector<std::int32_t>{};
    }

    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    sa::AnimManager anims;
    sa::AnimBlendClump clump;
    sa::PedPhysicsState ped;
    sa::PlayerPedState player;
    std::unique_ptr<sa::PedJumpContext> context;
    sa::PedDecisionMakers decisions;
    sa::CrtRandom random{12345};
    sa::PedReactionWorld reactions;
    sa::Vector3 playerPosition{0, 5.0f, 1.0f};
    bool playerExists{true};
    sa::PedThreatState vehicle;
    std::uint32_t ms{1000}, frame{};
    sa::PedIntelligence intelligence; // last: destroyed before the clump its tasks point into
};

void DecisionFiles() {
    sa::PedDecisionMakers makers;
    std::string error;
    Check(makers.LoadEventIndices(kPedEvents, &error), "the event indices load");
    Check(makers.eventIndices[7] == 0 && makers.eventIndices[9] == 1 && makers.eventIndices[12] == 2 &&
              makers.eventIndices[15] == 3 && makers.eventIndices[31] == 4,
          "events are numbered in file order");
    sa::PedDecisionMaker maker;
    Check(makers.LoadDecisionMaker(DecisionText(), maker, &error), "a decision maker file loads");
    const sa::PedDecision& shot = maker.decisions[3];
    Check(shot.tasks[0] == 911 && shot.tasks[1] == 415 && shot.tasks[5] == 200, "the tasks of the shot's row");
    Check(shot.probabilities[0][static_cast<std::size_t>(sa::PedEventSource::Friend)] == 5 &&
              shot.probabilities[0][static_cast<std::size_t>(sa::PedEventSource::Threat)] == 70 &&
              shot.probabilities[0][static_cast<std::size_t>(sa::PedEventSource::Player)] == 50 &&
              shot.probabilities[0][static_cast<std::size_t>(sa::PedEventSource::Neutral)] == 50,
          "the columns are friend, threat, player, neutral");
    Check(shot.probabilities[5][static_cast<std::size_t>(sa::PedEventSource::Threat)] == 232,
          "a probability keeps the low byte of its value (1000 -> 232)");
    Check(!shot.allowed[0][1] && shot.allowed[0][0] && shot.allowed[4][1] && !shot.allowed[4][0],
          "the first flag is for a ped in a vehicle, the second for one on foot");
    // The player's shot, with the three tasks CEventEditableResponse avoids: only the flee is
    // left (the duck has no chance for a player's shot, the look is avoided).
    for (std::uint32_t seed = 1; seed < 40; ++seed) {
        sa::CrtRandom random(seed);
        Check(sa::MakeDecision(shot, sa::PedEventSource::Player, false, 1700, 1200, 300, -1, random) == 911,
              "a player's shot makes a ped on foot flee");
    }
    // A stranger's shot: the flee and the duck share the chances.
    int flee = 0, duck = 0, look = 0;
    sa::CrtRandom rolls(99);
    for (int i = 0; i < 400; ++i) {
        const int task = sa::MakeDecision(shot, sa::PedEventSource::Neutral, false, 1700, 1200, 300, -1, rolls);
        flee += task == 911;
        duck += task == 415;
        look += task == 300;
    }
    Check(flee > 120 && duck > 120 && flee + duck == 400 && look == 0, "a stranger's shot: flee or duck, never the avoided look");
    // A sought task that the decision holds is returned without a roll.
    sa::CrtRandom random(7);
    Check(sa::MakeDecision(shot, sa::PedEventSource::Player, false, -1, -1, -1, 300, random) == 300 &&
              RandsTaken(7, random) == 0,
          "a sought task among the choices is taken without rand()");
    sa::CrtRandom vehicleRandom(7);
    Check(sa::MakeDecision(shot, sa::PedEventSource::Player, true, 1700, 1200, 300, -1, vehicleRandom) != 911,
          "a ped in a vehicle does not get the on-foot flee");
    sa::PedDecision none;
    sa::CrtRandom unused(7);
    Check(sa::MakeDecision(none, sa::PedEventSource::Player, false, -1, -1, -1, -1, unused) == 200 &&
              RandsTaken(7, unused) == 0,
          "an empty decision answers 200 without rand()");
}

void SourcesAndGeometry() {
    sa::PedReactionProfile profile;
    profile.acquaintances.masks[static_cast<std::size_t>(sa::AcquaintanceKind::Respect)] = sa::PedTypes::GetPedFlag(5);
    profile.acquaintances.masks[static_cast<std::size_t>(sa::AcquaintanceKind::Hate)] = sa::PedTypes::GetPedFlag(7);
    Check(sa::ComputeEventSourceType(profile, 4, true, 0) == sa::PedEventSource::Player, "the player is the player");
    Check(sa::ComputeEventSourceType(profile, 4, true, 5) == sa::PedEventSource::Friend, "a respected type is a friend");
    Check(sa::ComputeEventSourceType(profile, 4, true, 4) == sa::PedEventSource::Friend, "the same type is a friend");
    Check(sa::ComputeEventSourceType(profile, 4, true, 7) == sa::PedEventSource::Threat, "a hated type is a threat");
    Check(sa::ComputeEventSourceType(profile, 4, true, 8) == sa::PedEventSource::Neutral, "another type is neutral");
    Check(sa::ComputeEventSourceType(profile, 4, false, 0) == sa::PedEventSource::Neutral, "no ped behind the event is neutral");
    Check(sa::NodeHeadingFromVector(0, 5) == 0 && sa::NodeHeadingFromVector(5, 0) == 2 &&
              sa::NodeHeadingFromVector(0, -5) == 4 && sa::NodeHeadingFromVector(-5, 0) == 6,
          "the eighths go clockwise from north");
    // A vehicle at the origin heading +y at 0.4 per step.
    sa::PedThreatState car;
    car.moveSpeed = {0, 0.4f, 0};
    car.boxMin = {-1.0f, -2.4f, -0.7f};
    car.boxMax = {1.0f, 2.4f, 0.8f};
    car.isPlayersVehicle = true;
    Check(sa::ScanPedDanger(car, {0.5f, 10.0f, 0.0f}, true).approach, "a ped in the way within 50 steps is warned");
    Check(!sa::ScanPedDanger(car, {0.5f, 23.0f, 0.0f}, true).approach, "not beyond the 50 steps");
    Check(!sa::ScanPedDanger(car, {1.5f, 10.0f, 0.0f}, true).approach, "not beside the vehicle's width plus 0.35");
    Check(!sa::ScanPedDanger(car, {0.5f, -10.0f, 0.0f}, true).approach, "not behind it");
    sa::PedThreatState parked = car;
    parked.isPlayersVehicle = false;
    parked.status = 5;
    Check(!sa::ScanPedDanger(parked, {0.5f, 10.0f, 0.0f}, true).approach,
          "an abandoned vehicle that stops for peds warns nobody");
    sa::PedThreatState honking = car;
    honking.moveSpeed = {};
    honking.hornCounter = 10;
    Check(sa::ScanPedDanger(honking, {3.0f, 5.0f, 0.0f}, true).horn && !sa::ScanPedDanger(honking, {3.0f, 7.0f, 0.0f}, true).horn,
          "the player's horn reaches 7 m");
    std::array<sa::Vector3, 4> corners;
    sa::ComputeEntityBoundingBoxCorners(0.5f, car, corners);
    Check(std::fabs(corners[0].y - 2.75f) < 1e-4f && std::fabs(corners[1].y + 2.75f) < 1e-4f &&
              std::fabs(std::fabs(corners[0].x) - 1.35f) < 1e-4f && corners[0].x == -corners[3].x,
          "the box grows by the ped's radius: front corners first");
    const sa::Vector3 left = sa::ComputeMoveDirToAvoidEntity({-0.3f, 6.0f, 0.5f}, car);
    const sa::Vector3 right = sa::ComputeMoveDirToAvoidEntity({0.3f, 6.0f, 0.5f}, car);
    Check(left.x * right.x < 0.0f && std::fabs(left.y) < 1e-4f, "a ped steps to the side of the vehicle it is nearer to");
}

void ShotMakesPedFlee() {
    World w;
    Check(w.intelligence.AddReactionEvent(*w.context, w.Shot()), "the player's shot 5 m away joins the event group");
    w.Frame();
    Check(w.intelligence.lastResponseEvent == sa::ped_event::ShotFired &&
              w.intelligence.lastResponse.kind == sa::PedResponse::Kind::SmartFleeEntity && w.intelligence.lastResponse.scream,
          "the response is a screaming smart flee from who fired");
    const std::vector<std::int32_t> chain = w.Chain(w.intelligence.PersistentTask());
    Check(chain.size() == 4 && chain[0] == sa::ped_task::SmartFleeEntity && chain[1] == sa::ped_task::SmartFleePoint &&
              chain[2] == sa::ped_task::Wander,
          "CTaskComplexSmartFleeEntity runs SmartFleePoint and the flee's wander in the non-temporary slot");
    Check(w.intelligence.CurrentEventType() == sa::ped_event::ShotFired, "the shot is the handler's current event");
    Check(w.context->said == 0x15B, "the fleeing ped screams");
    // Another shot while fleeing is dropped: the current event has its type.
    Check(w.intelligence.AddReactionEvent(*w.context, w.Shot()), "a second shot joins the group");
    const std::uint32_t before = w.intelligence.responses;
    w.Frame();
    Check(w.intelligence.responses == before && w.intelligence.Events().group.empty(), "and is dropped by the handler");
    // Far from the threat and from where it started the flee ends.
    w.ped.matrix.position = {0, -90.0f, 1.0f};
    for (int i = 0; i < 100 && w.intelligence.PersistentTask(); ++i) {
        w.Frame();
    }
    Check(!w.intelligence.PersistentTask(), "60 m from the threat and from the start the flee is over");
    w.Frame();
    Check(w.intelligence.CurrentEventType() == -1, "and the handler forgets the shot");
    // A shot out of hearing does not affect the ped.
    World far;
    far.playerPosition = {0, 60.0f, 1.0f};
    Check(!far.intelligence.AddReactionEvent(*far.context, far.Shot()), "a shot 60 m away is not heard (45 m)");
    // A silent shot from behind is not noticed, one in front is.
    World silent;
    sa::PedReactionEvent quiet = silent.Shot();
    quiet.noSound = true;
    Check(silent.intelligence.AddReactionEvent(*silent.context, quiet), "a silenced shot in front of the ped is seen");
    silent.playerPosition = {0, -5.0f, 1.0f};
    quiet = silent.Shot();
    quiet.noSound = true;
    Check(!silent.intelligence.AddReactionEvent(*silent.context, quiet), "a silenced shot behind the ped is not");
    // The threat disappears: the flee is asked to stop.
    World gone;
    gone.intelligence.AddReactionEvent(*gone.context, gone.Shot());
    gone.Frame();
    Check(gone.intelligence.PersistentTask() != nullptr, "the flee began");
    gone.playerExists = false;
    for (int i = 0; i < 200 && gone.intelligence.PersistentTask(); ++i) {
        gone.Frame();
    }
    Check(!gone.intelligence.PersistentTask(), "without the entity the flee ends");
}

void AimMakesPedReact() {
    World w;
    sa::PedReactionEvent aim;
    aim.type = sa::ped_event::GunAimedAt;
    aim.source = {sa::PedThreat::Kind::Ped, 1};
    Check(w.intelligence.AddReactionEvent(*w.context, aim), "a gun aimed from 5 m in front joins the event group");
    w.Frame();
    Check(w.intelligence.lastResponse.kind == sa::PedResponse::Kind::ReactToGunAimedAt, "the response is CTaskComplexReactToGunAimedAt");
    std::vector<std::int32_t> chain = w.Chain(w.intelligence.PersistentTask());
    Check(!chain.empty() && chain[0] == sa::ped_task::ReactToGunAimedAt, "in the non-temporary slot");
    Check(!w.intelligence.AddReactionEvent(*w.context, aim), "an aim at a ped that already reacts does not affect it");
    bool handsUp = false, wander = false;
    for (int i = 0; i < 600 && w.intelligence.PersistentTask(); ++i) {
        // The host's turning: the heading follows the aiming rotation.
        w.ped.currentRotation = w.ped.aimingRotation;
        w.Frame();
        chain = w.Chain(w.intelligence.PersistentTask());
        handsUp = handsUp || (chain.size() == 2 && chain[1] == sa::ped_task::HandsUp);
        wander = wander || (chain.size() >= 2 && chain[1] == sa::ped_task::Wander);
    }
    Check(handsUp, "the ped faces the aimer and puts its hands up");
    Check(wander, "then walks away");
    // A ped whose stats say so cowers and then flees.
    World coward;
    coward.intelligence.reaction.statFlags = 0x80;
    coward.intelligence.AddReactionEvent(*coward.context, aim);
    bool cower = false;
    for (int i = 0; i < 100; ++i) {
        coward.ped.currentRotation = coward.ped.aimingRotation;
        coward.Frame();
        chain = coward.Chain(coward.intelligence.PersistentTask());
        cower = cower || (chain.size() == 2 && chain[1] == sa::ped_task::Cower);
    }
    Check(cower, "a cowardly ped cowers");
    // Behind the ped, or beyond its seeing range, the aim is not seen.
    World behind;
    behind.playerPosition = {0, -5.0f, 1.0f};
    Check(!behind.intelligence.AddReactionEvent(*behind.context, aim), "an aim from behind is not seen");
    World distant;
    distant.playerPosition = {0, 16.0f, 1.0f};
    Check(!distant.intelligence.AddReactionEvent(*distant.context, aim), "nor one beyond 15 m");
}

void VehicleMakesPedEvade() {
    int steps = 0, dives = 0, others = 0;
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        World w;
        w.random.Seed(seed);
        sa::PedReactionEvent e;
        e.type = sa::ped_event::PotentialGetRunOver;
        e.source = {sa::PedThreat::Kind::Vehicle, 2};
        Check(sa::ScanPedDanger(w.vehicle, w.ped.matrix.position, true).approach, "the vehicle's scan warns the ped");
        if (!w.intelligence.AddReactionEvent(*w.context, e)) {
            Check(false, "the run-over event joins the group");
            continue;
        }
        w.Frame();
        const sa::PedResponse::Kind kind = w.intelligence.lastResponse.kind;
        const sa::PedJumpTask* task = w.intelligence.ResponseTask();
        if (kind == sa::PedResponse::Kind::EvasiveStep) {
            ++steps;
            Check(task && task->Type() == sa::ped_task::ComplexEvasiveStep, "the step is a temporary response");
        } else if (kind == sa::PedResponse::Kind::EvasiveDiveAndGetUp) {
            ++dives;
            Check(task && task->Type() == sa::ped_task::EvasiveDiveAndGetUp, "the dive is a temporary response");
            Check(w.intelligence.CurrentEventType() == sa::ped_event::PotentialGetRunOver, "the run-over is the temporary event");
            bool dive = false, getUp = false;
            for (int i = 0; i < 600 && w.intelligence.ResponseTask(); ++i) {
                w.ped.currentRotation = w.ped.aimingRotation;
                w.Frame();
                const std::vector<std::int32_t> chain = w.Chain(w.intelligence.ResponseTask());
                dive = dive || (chain.size() == 2 && chain[1] == sa::ped_task::EvasiveDive);
                getUp = getUp || (chain.size() == 2 && chain[1] == sa::task_type::SimpleGetUp);
            }
            Check(dive && getUp && !w.intelligence.ResponseTask(), "the ped turns, dives, gets up and is done");
        } else {
            ++others;
        }
    }
    // In the middle of the bumper at this speed: a dive unless the first fifth of the rolls
    // (hands up).
    Check(dives > 30 && steps == 0 && others > 0 && others < 25, "in front of the bumper peds dive, a few put their hands up");
    // At the edge of the bumper they step aside.
    int edgeSteps = 0;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        World w;
        w.random.Seed(seed);
        w.vehicle.matrix.position.x = 0.95f;
        sa::PedReactionEvent e;
        e.type = sa::ped_event::PotentialGetRunOver;
        e.source = {sa::PedThreat::Kind::Vehicle, 2};
        if (w.intelligence.AddReactionEvent(*w.context, e)) {
            w.Frame();
            edgeSteps += w.intelligence.lastResponse.kind == sa::PedResponse::Kind::EvasiveStep;
            if (w.intelligence.lastResponse.kind == sa::PedResponse::Kind::EvasiveStep) {
                bool step = false;
                for (int i = 0; i < 300 && w.intelligence.ResponseTask(); ++i) {
                    w.ped.currentRotation = w.ped.aimingRotation;
                    w.Frame();
                    const std::vector<std::int32_t> chain = w.Chain(w.intelligence.ResponseTask());
                    step = step || (chain.size() == 2 && chain[1] == sa::ped_task::EvasiveStep);
                }
                Check(step && !w.intelligence.ResponseTask(), "the ped turns, steps aside and is done");
            }
        }
    }
    Check(edgeSteps > 30, "at the edge of the bumper peds step aside");
    // A fleeing ped that is about to be run over evades, then goes on fleeing.
    World w;
    w.intelligence.AddReactionEvent(*w.context, w.Shot());
    w.Frame();
    sa::PedReactionEvent e;
    e.type = sa::ped_event::PotentialGetRunOver;
    e.source = {sa::PedThreat::Kind::Vehicle, 2};
    w.random.Seed(3);
    w.intelligence.AddReactionEvent(*w.context, e);
    w.Frame();
    if (w.intelligence.ResponseTask()) {
        Check(w.intelligence.PersistentTask() != nullptr, "the flee waits below the evasion");
        for (int i = 0; i < 600 && w.intelligence.ResponseTask(); ++i) {
            w.ped.currentRotation = w.ped.aimingRotation;
            w.Frame();
        }
        // The handler takes the stored event back the frame after the temporary one is cleared.
        w.Frame();
        w.Frame();
        Check(w.intelligence.PersistentTask() != nullptr && w.intelligence.CurrentEventType() == sa::ped_event::ShotFired,
              "after the evasion the flee and its event are current again");
    }
}

}

// The ped cheats (docs/notes/cheats.ru.md, rows 14, 15, 16, 69): CEventAcquaintancePedHate with
// task 1000, ComputePedThreatResponse, the acquaintances they write and LaRiotsActiveHere.
void PedCheats() {
    sa::PedAcquaintances a;
    a.masks[static_cast<std::size_t>(sa::AcquaintanceKind::Like)] = 0x3;
    sa::SetAsAcquaintance(a, sa::AcquaintanceKind::Hate, 0x1);
    Check(a.masks[4] == 0x1 && a.masks[1] == 0x2, "SetAsAcquaintance moves the bits to the new kind");
    a.masks[4] = 0x4;
    sa::SetAsAcquaintance(a, sa::AcquaintanceKind::Hate, 0x6);
    Check(a.masks[4] == 0x4 && a.masks[1] == 0x2, "and does nothing when one of the bits is already set (0x608DA0)");

    sa::PedTypes types;
    sa::MayhemPedTypes(types);
    bool hate = true;
    for (unsigned type = 4; type <= 22; ++type) {
        hate = hate && types.GetPedTypeAcquaintances(sa::AcquaintanceKind::Hate, type) == 0xFFFFFu;
    }
    Check(hate && types.GetPedTypeAcquaintances(sa::AcquaintanceKind::Hate, 23) == 0 &&
              types.GetPedTypeAcquaintances(sa::AcquaintanceKind::Hate, 3) == 0,
          "Mayhem makes types 4..22 hate 0xFFFFF");

    sa::CrtRandom random(77);
    sa::CrtRandom copy(77);
    static constexpr std::int32_t kWeapons[5] = {22, 5, 25, 31, 35};
    const std::int32_t expected = kWeapons[copy.Next() % 5];
    Check(sa::CheatCivilianWeapon(4, true, false, random) == expected, "an armed civilian gets rand() % 5 of the table");
    const std::uint32_t state = random.State();
    Check(sa::CheatCivilianWeapon(7, true, true, random) == 0 && sa::CheatCivilianWeapon(5, false, false, random) == 0 &&
              random.State() == state,
          "gang members and civilians without the flags take no rand()");
    Check(sa::CheatCivilianWeapon(5, false, true, random) != 0, "Mayhem arms civilians too");

    sa::PedDamagePersonality in;
    in.source = {sa::PedThreat::Kind::Ped, 1};
    in.taskId = sa::ped_task::KillPedOnFoot;
    Check(sa::ComputePedThreatResponse(in).kind == sa::PedResponse::Kind::KillPedOnFoot, "task 1000 is the kill");
    in.sourceWeaponMelee = false;
    Check(sa::ComputePedThreatResponse(in).kind == sa::PedResponse::Kind::SmartFleeEntity,
          "an unarmed ped flees from a gun instead");
    in.wantedByPolice = true;
    in.sourcePedType = 6;
    Check(sa::ComputePedThreatResponse(in).task == sa::ped_task::FleeAnyMeans, "a wanted ped flees a cop by any means");
    in.source = {};
    Check(sa::ComputePedThreatResponse(in).kind == sa::PedResponse::Kind::None, "no acquaintance, no response");

    sa::PedReactionProfile profile;
    sa::PedThreatState other;
    Check(sa::AcquaintancePedAffectsPed(profile, true, true, other), "a hate event affects a living ped");
    profile.onFire = true;
    Check(!sa::AcquaintancePedAffectsPed(profile, true, true, other), "not a ped on fire");
    profile.onFire = false;
    other.alive = false;
    Check(!sa::AcquaintancePedAffectsPed(profile, true, true, other), "nor against a dead acquaintance");
    other.alive = true;
    profile.group = other.group = 2;
    Check(!sa::AcquaintancePedAffectsPed(profile, true, true, other), "nor between members of one group");

    Check(sa::LaRiotsActiveHere({0, 0, 950.0f}, true, false) && !sa::LaRiotsActiveHere({0, 0, 950.5f}, true, false),
          "the Riot cheat holds anywhere up to z 950");
    Check(sa::LaRiotsActiveHere({0, 0, std::nanf("")}, true, false), "an unordered height goes on (0x441C30)");
    Check(!sa::LaRiotsActiveHere({2000.0f, -1500.0f, 10.0f}, false, false) &&
              sa::LaRiotsActiveHere({2000.0f, -1500.0f, 10.0f}, false, true) &&
              sa::LaRiotsActiveHere({1000.0f, -1500.0f, 10.0f}, false, true) &&
              !sa::LaRiotsActiveHere({2824.0f, -1500.0f, 10.0f}, false, true) &&
              sa::LaRiotsActiveHere({1625.0f, -1500.0f, 10.0f}, false, true) &&
              !sa::LaRiotsActiveHere({100.0f, -1500.0f, 10.0f}, false, true),
          "the scripts' riots hold in the two LA rectangles, open at their edges");

    World w;
    Check(sa::CheatPedAttacksPlayer(w.intelligence, *w.context, {sa::PedThreat::Kind::Ped, 1}),
          "EverybodyAttacksPlayer adds the hate event");
    Check((w.intelligence.reaction.acquaintances.masks[4] & sa::PedTypes::GetPedFlag(0)) != 0,
          "and the ped hates the player's type");
    w.Frame();
    Check(w.intelligence.lastResponseEvent == sa::ped_event::AcquaintancePedHate &&
              w.intelligence.lastResponse.kind == sa::PedResponse::Kind::KillPedOnFoot,
          "the ped answers with CTaskComplexKillPedOnFoot against the player");
    World m;
    m.intelligence.reaction.onFire = true;
    Check(!sa::CheatPedMayhem(m.intelligence, *m.context, {sa::PedThreat::Kind::Ped, 1}),
          "Mayhem's event does not reach a ped on fire");
    Check((m.intelligence.reaction.acquaintances.masks[4] & sa::PedTypes::GetPedFlag(22)) != 0,
          "but its acquaintances change");
    Check(!sa::CheatPedMayhem(m.intelligence, *m.context, {}), "without a closest ped there is no event");
}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc == 2) {
        return Compare(argv[1]);
    }
    DecisionFiles();
    SourcesAndGeometry();
    ShotMakesPedFlee();
    AimMakesPedReact();
    VehicleMakesPedEvade();
    PedCheats();
    if (failures == 0) {
        std::cout << "ped reactions: all checks passed\n";
    }
    return failures == 0 ? 0 : 1;
}
