// The ped combat port (PedCombat.h): with a fixture from tools/prepare_ped_combat_oracle.py the
// decision (IsKillTaskAppropriate, ComputePersonalityResponseToDamage), ChooseAttackAI and the
// fighting control's command and timing are compared with gta_sa.exe 1.0 US bit for bit. Without
// one, behaviour on a flat floor: a punched civilian whose decision maker says fight runs
// CTaskComplexKillPedOnFoot, closes in and drives a CTaskSimpleFight; a shooter makes it flee;
// the same damage again is not answered; a dead target ends the fight.
#include "Fight.h"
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

// rand() counted through a generator that counts.
struct CountingRandom {
    explicit CountingRandom(std::uint32_t seed) : random(seed) {}
    sa::CrtRandom random;
};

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

std::string Describe(const sa::PedResponse& r) {
    std::ostringstream out;
    switch (r.kind) {
    case sa::PedResponse::Kind::None: out << "none"; break;
    case sa::PedResponse::Kind::KillPedOnFoot: out << "kill 1 4294967295 0 0 0 1"; break;
    case sa::PedResponse::Kind::SmartFleeEntity:
        out << "flee 1 " << (r.scream ? 1 : 0) << ' ' << std::hex;
        out.width(8);
        out.fill('0');
        out << Bits(r.safeDistance) << std::dec << ' ' << r.time << ' ' << r.positionCheckPeriod << ' ' << std::hex;
        out.width(8);
        out << Bits(r.positionChangeTolerance) << std::dec;
        break;
    case sa::PedResponse::Kind::NotPorted: out << "np " << r.task; break;
    default: out << "other " << static_cast<int>(r.kind); break;
    }
    return out.str();
}

// --- The comparison with the executable ---------------------------------------------------

int Compare(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot read " << path << '\n';
        return 1;
    }
    int kills = 0, personalities = 0, chooses = 0, controls = 0, failed = 0;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        const auto fail = [&](const std::string& what) {
            if (failed < 20) {
                std::cerr << "DIFFERS (" << what << "): " << line << '\n';
            }
            ++failed;
        };
        if (kind == "kill") {
            int mission, pedWeapon, sourceWeapon, expected;
            std::string eq;
            in >> mission >> pedWeapon >> sourceWeapon >> eq >> expected;
            ++kills;
            if (sa::IsKillTaskAppropriate(mission != 0, pedWeapon < 16, sourceWeapon < 16) != (expected != 0)) {
                fail("IsKillTaskAppropriate");
            }
        } else if (kind == "personality") {
            sa::PedDamagePersonality p;
            int mission, wanted, pedWeapon, sourceWeapon, inVehicle, hasVehicle, driver, duck;
            std::uint32_t seed;
            std::string eq;
            in >> p.taskId >> mission >> wanted >> pedWeapon >> sourceWeapon >> p.sourcePedType >> inVehicle >>
                hasVehicle >> driver >> duck >> seed >> eq;
            std::string rest;
            std::getline(in, rest);
            std::istringstream tail(rest);
            std::vector<std::string> tokens;
            for (std::string t; tail >> t;) {
                tokens.push_back(t);
            }
            const int expectedRands = std::stoi(tokens.back());
            const int expectedSaid = std::stoi(tokens[tokens.size() - 2]);
            tokens.resize(tokens.size() - 2);
            if (!tokens.empty() && tokens.back() == "unset") {
                tokens.pop_back();
            }
            std::string expected;
            for (const std::string& t : tokens) {
                expected += (expected.empty() ? "" : " ") + t;
            }
            p.source = {sa::PedThreat::Kind::Ped, 1};
            p.createdByMission = mission != 0;
            p.wantedByPolice = wanted != 0;
            p.pedWeaponMelee = pedWeapon < 16;
            p.sourceWeaponMelee = sourceWeapon < 16;
            p.sourceIsPlayer = p.sourcePedType == 0 || p.sourcePedType == 1;
            p.inVehicle = inVehicle != 0;
            p.hasVehicle = hasVehicle != 0;
            p.vehicleDriver = driver != 0;
            p.hasDuckTask = duck != 0;
            sa::CrtRandom random(seed);
            std::int32_t said = -1;
            const sa::PedResponse response = sa::ComputePersonalityResponseToDamage(p, random, said);
            ++personalities;
            if (Describe(response) != expected) {
                fail("response " + Describe(response));
            } else if (said != expectedSaid) {
                fail("said " + std::to_string(said));
            } else if (RandsTaken(seed, random) != expectedRands) {
                fail("rand count");
            }
        } else if (kind == "choose") {
            int combo, flags, allowed, spares, ground, expected, rands;
            std::uint32_t seed;
            std::string eq;
            in >> combo >> flags >> allowed >> spares >> ground >> seed >> eq >> expected >> rands;
            sa::CrtRandom random(seed);
            const std::int32_t roll = random.Next();
            bool asked = false;
            const std::int16_t move = sa::ChooseAttackAIMove(static_cast<std::uint8_t>(flags), static_cast<std::int8_t>(combo),
                                                             static_cast<std::uint8_t>(allowed), spares != 0, roll, [&] {
                                                                 asked = true;
                                                                 return ground != 0;
                                                             });
            ++chooses;
            if (move != expected || rands != 1) {
                fail("move " + std::to_string(move));
            }
        } else if (kind == "control") {
            int hadFight, combo, rate, flags, mission, cop, style, weapon, targetType;
            std::uint32_t now, attack, block, seed;
            std::string eq;
            sa::FightingControlState state;
            sa::FightingControlInputs ci;
            in >> hadFight >> combo;
            ci.fightRange = F(in);
            in >> rate >> flags >> mission >> cop >> style >> weapon >> now;
            ci.timeStep = F(in);
            in >> attack >> block;
            ci.pedPosition = V(in);
            ci.pedCurrentRotation = F(in);
            in >> targetType;
            ci.target.position = V(in);
            in >> seed >> eq;
            int expectedCommand, expectedRands;
            std::uint32_t expectedAttack, expectedBlock;
            in >> expectedCommand >> expectedAttack >> expectedBlock;
            const float expectedRange = F(in);
            in >> expectedRands;
            ci.fightJustCreated = hadFight == 0;
            ci.comboSet = static_cast<std::int8_t>(combo);
            ci.shootingRate = static_cast<std::uint8_t>(rate);
            ci.statFlags = static_cast<std::uint16_t>(flags);
            ci.createdByMission = mission != 0;
            ci.isCop = cop != 0;
            ci.fightingStyle = static_cast<std::uint8_t>(style);
            ci.activeWeapon = weapon;
            ci.now = now;
            ci.target.exists = true;
            ci.target.type = static_cast<std::uint8_t>(targetType);
            state.attackTimer = attack;
            state.blockTimer = block;
            sa::CrtRandom random(seed);
            const std::int8_t command = sa::FightingControlCommand(state, ci, random);
            ++controls;
            if (command != expectedCommand) {
                fail("command " + std::to_string(command));
            } else if (state.attackTimer != expectedAttack || state.blockTimer != expectedBlock) {
                fail("timers " + std::to_string(state.attackTimer) + " " + std::to_string(state.blockTimer));
            } else if (Bits(state.attackRange) != Bits(expectedRange)) {
                fail("range");
            } else if (RandsTaken(seed, random) != expectedRands) {
                fail("rand count " + std::to_string(RandsTaken(seed, random)));
            }
        }
    }
    std::cout << "ped combat comparison: " << kills << " kill checks, " << personalities << " personality responses, "
              << chooses << " attack choices, " << controls << " fighting control steps: " << failed << " differ\n";
    return failed == 0 && kills > 0 && personalities > 0 && chooses > 0 && controls > 0 ? 0 : 1;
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

// Event 9 of a decision maker whose only answer to the player is `task` (the columns are friend,
// threat, player, neutral, then in a vehicle and on foot).
std::string DecisionText(int task) {
    const std::string empty = "-1,0.0,0.0,0.0,0.0,0,0,0,0,0,0,0,0,";
    std::ostringstream row;
    row << "9,4," << task << ",0.000000,0.000000,100.000000,0.000000,0,1,0,0,0,0,0,0," << empty << empty << empty
        << empty << empty;
    return "data values2:\n" + row.str() + "\n";
}

const char* kPedEvents = "EVENT_DRAGGED_OUT_CAR 7 \n\nEVENT_DAMAGE 9 \n\nEVENT_POTENTIAL_GET_RUN_OVER 12 \n\n"
                         "EVENT_SHOT_FIRED 15 \n\nEVENT_GUN_AIMED_AT 31 \n";

// A civilian at the origin facing +y, the player in front of it.
struct World {
    explicit World(int task) {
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
        Check(decisions.LoadDefaults([task](std::string_view name, std::string& text) {
            if (name != "R_Tough.ped") {
                return false;
            }
            text = DecisionText(task);
            return true;
        }, &error), "the decision makers load: " + error);
        reactions.decisions = &decisions;
        reactions.random = &random;
        reactions.threat = [this](const sa::PedThreat& threat, sa::PedThreatState& state) {
            if (threat.kind == sa::PedThreat::Kind::Ped && threat.id == 1 && playerExists) {
                state = {};
                state.matrix.position = playerPosition;
                state.pedType = 0;
                state.meleeWeapon = playerMelee;
                state.health = playerHealth;
                return true;
            }
            return false;
        };
        context->reactions = &reactions;
        context->profile = &intelligence.reaction;
        context->combat = &combat;
        context->combatProfile = &profile;
        intelligence.reaction.decisionMakerType = 3; // R_Tough
        combat.fightRange = [](const sa::FightTask&) { return 1.0f; };
        combat.defaultRange = 1.0f;
        combat.abortFight = [](sa::FightTask&, std::int32_t) { return true; };
        for (int i = 0; i < 5; ++i) {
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

    void Punch(std::int32_t weapon = 0) {
        sa::PedDamageEvent e;
        e.source = 77;
        e.sourceType = sa::DamageSource::Ped;
        e.weapon = weapon;
        e.piece = 3;
        e.startTime = ms;
        e.response.damageCalculated = true;
        e.response.damageHealth = 5.0f;
        sa::PedDamageWorld w;
        w.playerPed = sa::PedDamageWorld::PlayerPed::Other;
        intelligence.AddDamageEvent(*context, e, w, {sa::PedThreat::Kind::Ped, 1});
    }

    std::vector<std::int32_t> Chain() const {
        const sa::PedJumpTask* task = intelligence.PersistentTask();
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
    sa::CrtRandom random{4242};
    sa::PedReactionWorld reactions;
    sa::PedCombatAttack combat;
    sa::PedCombatProfile profile;
    sa::Vector3 playerPosition{0, 5.0f, 1.0f};
    bool playerExists{true}, playerMelee{true};
    float playerHealth{100.0f};
    std::uint32_t ms{1000}, frame{};
    sa::PedIntelligence intelligence; // last: destroyed before the clump its tasks point into
};

void PersonalityBranches() {
    sa::CrtRandom random(7);
    std::int32_t said = 0;
    sa::PedDamagePersonality p;
    p.source = {sa::PedThreat::Kind::Ped, 1};
    p.taskId = sa::ped_task::KillPedOnFoot;
    Check(sa::ComputePersonalityResponseToDamage(p, random, said).kind == sa::PedResponse::Kind::KillPedOnFoot && said == -1,
          "1000 against a punch: the kill, silently");
    p.sourceWeaponMelee = false;
    Check(sa::ComputePersonalityResponseToDamage(p, random, said).kind == sa::PedResponse::Kind::SmartFleeEntity,
          "1000 against a gun with bare hands: the flee");
    p.createdByMission = true;
    Check(sa::ComputePersonalityResponseToDamage(p, random, said).kind == sa::PedResponse::Kind::KillPedOnFoot,
          "a mission ped fights a gun");
    p = {};
    p.source = {sa::PedThreat::Kind::Ped, 1};
    p.taskId = sa::ped_task::SmartFleeEntity;
    Check(sa::ComputePersonalityResponseToDamage(p, random, said).kind == sa::PedResponse::Kind::SmartFleeEntity &&
              said == 0xB2,
          "911: the flee and the cry");
    p.taskId = sa::ped_task::NoneQuiet;
    Check(sa::ComputePersonalityResponseToDamage(p, random, said).kind == sa::PedResponse::Kind::None, "251: nothing");
    Check(sa::WeaponAtStartOfFight(false, 0, 8, 100, false) == 22 && sa::WeaponAtStartOfFight(false, 0, 4, 100, false) == 0 &&
              sa::WeaponAtStartOfFight(false, 0, 17, 100, false) == 4 && sa::WeaponAtStartOfFight(false, 0, 17, 300, false) == 22 &&
              sa::WeaponAtStartOfFight(true, 0, 8, 100, false) == 0,
          "GiveWeaponAtStartOfFight: gangs a pistol, criminals a knife or a pistol, civilians and mission peds nothing");
}

void PunchedPedFightsBack() {
    World w(sa::ped_task::KillPedOnFoot);
    w.Punch();
    w.Frame();
    Check(w.intelligence.lastDamageDecision == sa::ped_task::KillPedOnFoot, "the decision maker answers the punch with 1000");
    Check(w.intelligence.lastResponseEvent == sa::ped_event::Damage &&
              w.intelligence.lastResponse.kind == sa::PedResponse::Kind::KillPedOnFoot,
          "ComputePersonalityResponseToDamage gives CTaskComplexKillPedOnFoot");
    std::vector<std::int32_t> chain = w.Chain();
    Check(chain.size() >= 3 && chain[0] == sa::ped_task::KillPedOnFoot && chain[1] == sa::ped_task::ComplexKillPedOnFootMelee &&
              chain[2] == sa::ped_task::SeekEntity,
          "the kill task runs the melee task, which seeks the player 5 m away");
    Check(w.intelligence.CurrentEventType() == sa::ped_event::Damage, "the damage is the handler's current event");
    // The same damage again is not answered anew.
    const std::uint32_t responses = w.intelligence.responses;
    w.Punch();
    w.Frame();
    Check(w.intelligence.responses == responses, "a second punch of the same source and weapon gets no new answer");
    // The player steps up: the melee task starts the fighting control and the fight.
    w.playerPosition = {0, 0.7f, 1.0f};
    for (int i = 0; i < 80; ++i) {
        w.Frame();
    }
    chain = w.Chain();
    Check(chain.size() == 3 && chain[2] == sa::ped_task::SimpleFightingControl,
          "within the strike range the melee task runs CTaskSimpleFightingControl");
    Check(w.combat.fight != nullptr && w.combat.commands > 0, "which makes and steers a CTaskSimpleFight");
    bool attacked = false;
    for (int i = 0; i < 600 && !attacked; ++i) { // the first attack waits up to 8.3 s at a rate of 0
        w.Frame();
        attacked = w.combat.lastCommand == sa::fight_command::Attack;
    }
    Check(attacked, "and orders an attack once the attack timer runs out");
    // The player walks away beyond 8 m: the ped gives chase again.
    w.playerPosition = {0, 12.0f, 1.0f};
    w.Frame();
    w.Frame();
    chain = w.Chain();
    Check(chain.size() >= 3 && chain[2] == sa::ped_task::SeekEntity, "beyond the chase range it seeks the player again");
    // The target dies: the kill task ends.
    w.playerHealth = 0.0f;
    for (int i = 0; i < 10 && w.intelligence.PersistentTask(); ++i) {
        w.Frame();
    }
    Check(!w.intelligence.PersistentTask(), "a dead target ends the kill task");
}

void ShooterMakesPedFlee() {
    World w(sa::ped_task::KillPedOnFoot);
    w.playerMelee = false;
    w.Punch(22);
    w.Frame();
    Check(w.intelligence.lastResponse.kind == sa::PedResponse::Kind::SmartFleeEntity,
          "against an armed player an unarmed civilian flees (IsKillTaskAppropriate)");
    const std::vector<std::int32_t> chain = w.Chain();
    Check(!chain.empty() && chain[0] == sa::ped_task::SmartFleeEntity, "CTaskComplexSmartFleeEntity runs");
}

void QuietPedIgnores() {
    World w(sa::ped_task::NoneQuiet);
    w.Punch();
    w.Frame();
    Check(w.intelligence.lastDamageDecision == sa::ped_task::NoneQuiet && !w.intelligence.PersistentTask(),
          "251: the punched ped does nothing");
}

} // namespace

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc == 2) {
        return Compare(argv[1]);
    }
    PersonalityBranches();
    PunchedPedFightsBack();
    ShooterMakesPedFlee();
    QuietPedIgnores();
    if (failures == 0) {
        std::cout << "ped combat: all checks passed\n";
    }
    return failures == 0 ? 0 : 1;
}
