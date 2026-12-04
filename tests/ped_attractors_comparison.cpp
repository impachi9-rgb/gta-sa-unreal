// The ped attractor population against the gta_sa.exe 1.0 US instructions (bug 290): the fixture of
// tools/prepare_ped_attractors_oracle.py holds each case, the calls the exe made with their
// arguments (floats as bits) and its result. The port gets the same answers through
// GenerateAtAttractorsSteps / AddPedAtAttractorSteps and must make the same calls in the same
// order, return the same result and leave rand() in the same state.
//   G: CPopulation::GeneratePedsAtAttractors (0x615970) with GetRandom2dEffect (0x533410).
//   B: CPopulation::AddPedAtAttractor (0x614210) with PlacePedAtEffect (0x5EA390).
//   P: CPopulation::PedMICanBeCreatedAtThisAttractor (0x6110E0).
#include "PedAttractors.h"
#include "PedAttractorsWorld.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

float F(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

std::uint32_t B(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

std::string S(std::uint32_t v) { return std::to_string(v); }
std::string S(std::int32_t v) { return std::to_string(v); }
std::string U(std::int32_t v) { return std::to_string(static_cast<std::uint32_t>(v)); }

sa::Vector3 V(const std::uint32_t (&v)[3]) { return {F(v[0]), F(v[1]), F(v[2])}; }
std::string Bits(const sa::Vector3& v) { return S(B(v.x)) + ' ' + S(B(v.y)) + ' ' + S(B(v.z)); }

std::array<char, 8> Script(const std::string& hex) {
    std::array<char, 8> out{};
    for (std::size_t i = 0; i < 8 && 2 * i + 1 < hex.size(); ++i) {
        out[i] = static_cast<char>(std::stoi(hex.substr(2 * i, 2), nullptr, 16));
    }
    return out;
}

sa::Matrix ReadMatrix(std::istringstream& row) {
    std::uint32_t m[12];
    for (auto& v : m) row >> v;
    sa::Matrix out;
    out.right = {F(m[0]), F(m[1]), F(m[2])};
    out.forward = {F(m[3]), F(m[4]), F(m[5])};
    out.up = {F(m[6]), F(m[7]), F(m[8])};
    out.position = {F(m[9]), F(m[10]), F(m[11])};
    return out;
}

// An 'x' row: the C2dEffect and, last, the HasEmptySlot answer.
sa::PedAttractorEffect ReadEffect(const std::string& line, int& empty) {
    std::istringstream row(line);
    std::string tag, hex;
    std::uint32_t pos[3], queue[3], use[3], forward[3];
    int effectType, type, prob, f36, flags;
    row >> tag;
    for (auto& v : pos) row >> v;
    row >> effectType;
    for (auto& v : queue) row >> v;
    for (auto& v : use) row >> v;
    for (auto& v : forward) row >> v;
    row >> type >> prob >> f36 >> flags >> hex >> empty;
    sa::PedAttractorEffect fx;
    fx.position = V(pos);
    fx.effectType = static_cast<std::uint8_t>(effectType);
    fx.queueDir = V(queue);
    fx.useDir = V(use);
    fx.forwardDir = V(forward);
    fx.attractorType = static_cast<std::int8_t>(type);
    fx.probability = static_cast<std::uint8_t>(prob);
    fx.field36 = static_cast<std::uint8_t>(f36);
    fx.flags = static_cast<std::uint8_t>(flags);
    fx.script = Script(hex);
    return fx;
}

std::string Join(const std::vector<std::string>& lines) {
    std::string out;
    for (const auto& line : lines) out += "  " + line + "\n";
    return out;
}

struct Reader {
    std::ifstream in;
    std::string pending;
    bool has{};
    bool Next(std::string& line) {
        if (has) {
            line = pending;
            has = false;
            return true;
        }
        return static_cast<bool>(std::getline(in, line));
    }
    void Back(const std::string& line) {
        pending = line;
        has = true;
    }
};

// Events up to and including the 'R' row.
std::vector<std::string> Events(Reader& r, std::string& result) {
    std::vector<std::string> events;
    std::string line;
    while (r.Next(line)) {
        if (!line.empty() && line[0] == 'R') {
            result = line;
            break;
        }
        events.push_back(line);
    }
    return events;
}

}

// The slot bookkeeping (PedAttractorRegistry) and the spread measure, without the executable.
int Behaviour() {
    int failures = 0;
    const auto check = [&failures](bool ok, const char* what) {
        if (!ok) {
            ++failures;
            std::cerr << "behaviour: " << what << '\n';
        }
    };
    sa::PedAttractorRegistry registry;
    sa::PedAttractorEffect seat, atm, light, odd;
    seat.attractorType = sa::attractor_type::kSeat;
    atm.attractorType = sa::attractor_type::kAtm;
    light.effectType = 0;
    odd.attractorType = 11;
    check(registry.HasEmptySlot(1, 0, seat), "a seat nobody uses has a slot");
    registry.RegisterPed(1, 0, seat, 10);
    check(!registry.HasEmptySlot(1, 0, seat), "a seat takes one ped");
    check(registry.HasEmptySlot(1, 1, seat) && registry.HasEmptySlot(2, 0, seat), "other effects stay free");
    for (int ped = 20; ped < 24; ++ped) registry.RegisterPed(3, 0, atm, ped);
    check(registry.HasEmptySlot(3, 0, atm), "a cash machine takes five (four in)");
    registry.RegisterPed(3, 0, atm, 24);
    check(!registry.HasEmptySlot(3, 0, atm), "a cash machine takes five");
    check(registry.Count() == 2 && registry.PedsAt(3, 0) == 5, "two attractors");
    registry.DeregisterPed(10);
    check(registry.HasEmptySlot(1, 0, seat) && registry.Count() == 1, "the seat's attractor goes with its ped");
    check(!registry.HasEmptySlot(1, 0, light) && !registry.HasQueueTailArrivedAtSlot(1, 0, light), "not an attractor");
    check(registry.HasEmptySlot(1, 0, odd), "an unknown attractor type has a slot (the switch default)");
    registry.RemoveEntity(3);
    check(registry.Count() == 0, "the entity's attractors go with it");
    check(sa::PedAttractorRegistry::MaxPeds(sa::attractor_type::kPizza) == 5 &&
              sa::PedAttractorRegistry::MaxPeds(sa::attractor_type::kStep) == 1,
          "capacities of 0x5EE6E0 and 0x5EEBD0");
    std::vector<sa::PopulationPed> peds(4);
    peds[0].position = {-10.f, 5.f, 0.f};
    peds[1].position = {-10.f, 7.f, 0.f};
    peds[2].position = {12.f, 0.f, 0.f};
    peds[2].attractorEntity = 4;
    peds[3].position = {200.f, 0.f, 0.f};
    const sa::PopulationSpread spread = sa::MeasurePopulationSpread(peds, {0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, 60.f);
    check(spread.peds == 3 && spread.left == 2 && spread.right == 1 && spread.atAttractors == 1 && spread.cells == 2,
          "spread counts");
    check(std::fabs(spread.meanNearest - (2.f + 2.f + std::sqrt(22.f * 22.f + 25.f)) / 3.f) < 1e-3f, "mean nearest ped");
    std::cout << "ped_attractors behaviour: " << failures << " failures\n";
    return failures;
}

int QueryFixture(const char* path) {
    std::ifstream input(path);
    if (!input) { return 2; }
    using U = std::uint32_t;
    namespace pa = sa::ped_attractor;
    std::string line;
    int cases = 0, failures = 0;
    while (std::getline(input, line)) {
        const auto split = line.find('|');
        if (split == std::string::npos) { return 2; }
        std::istringstream parameters(line.substr(0, split)), expected(line.substr(split+1));
        parameters >> std::hex; expected >> std::hex;
        std::vector<U> words, wanted;
        U value;
        while (parameters >> value) { words.push_back(value); }
        while (expected >> value) { wanted.push_back(value); }
        std::size_t cursor = 0;
        auto next = [&] { return words.at(cursor++); };
        auto vector = [&] { const float x = F(next()), y = F(next()), z = F(next()); return sa::Vector3{x,y,z}; };
        const auto seed = next();
        const auto slot = std::bit_cast<std::int32_t>(next());
        pa::Parameters p;
        p.hasEffect = next() != 0;
        const auto alias = next(), mutate = next();
        p.position = vector(); p.queueDirection = vector(); p.useDirection = vector();
        p.spacing = F(next()); p.queueTime = F(next()); p.shuffleTime = F(next());
        p.deltaPosition = F(next()); p.deltaHeading = F(next());
        std::vector<std::int32_t> attracted, arrived;
        const auto attractedCount = next();
        for (U i = 0; i < attractedCount; ++i) { attracted.push_back(static_cast<std::int32_t>(next())); }
        const auto arrivedCount = next();
        for (U i = 0; i < arrivedCount; ++i) { arrived.push_back(static_cast<std::int32_t>(next())); }
        const auto ped = static_cast<std::int32_t>(next());
        const auto pairCount = next();
        std::vector<pa::TaskPair> pairs;
        for (U i = 0; i < pairCount; ++i) {
            pa::TaskPair pair;
            pair.ped = next(); pair.task = next(); pair.slot = std::bit_cast<std::int32_t>(next());
            pair.matchId = std::bit_cast<std::int32_t>(next()); pair.usedTask = next() != 0;
            pairs.push_back(pair);
        }
        if (cursor != words.size()) { return 2; }
        sa::CrtRandom random(seed);
        std::vector<U> actual{B(pa::ComputeAttractTime(p, false)), B(pa::ComputeAttractTime(p, true)),
            B(pa::ComputeDeltaPos(p, random)), B(pa::ComputeDeltaHeading(p, random))};
        sa::Vector3 external{11,12,13};
        auto& position = alias == 0 ? external : alias == 1 ? p.position : p.queueDirection;
        pa::ComputeAttractPos(p, slot, position, random);
        actual.insert(actual.end(), {B(position.x), B(position.y), B(position.z)});
        float heading = 17;
        pa::ComputeAttractHeading(p, slot, heading, random);
        actual.insert(actual.end(), {B(heading), random.State(), pa::IsRegisteredWithPed(attracted, arrived, ped),
            !arrived.empty() && pa::IsAtHeadOfQueue(arrived, ped), static_cast<U>(pa::GetQueueSlot(arrived, ped)),
            static_cast<U>(pa::GetHeadOfQueue(arrived))});
        auto state = [](const pa::TaskPair& pair) { return std::vector<U>{pair.ped, pair.task,
            static_cast<U>(pair.slot), static_cast<U>(pair.matchId), pair.usedTask}; };
        std::vector<U> events;
        pa::AbortPedTasks(pairs, [&](U task, pa::TaskPair& pair) {
            const auto snapshot = state(pair);
            events.insert(events.end(), {static_cast<U>(&pair-pairs.data()), task});
            events.insert(events.end(), snapshot.begin(), snapshot.end());
            if (mutate) {
                pair.ped = 7; pair.task = 0; pair.slot = 321;
                pair.matchId = std::bit_cast<std::int32_t>(static_cast<U>(pair.matchId)^0x1234u);
                pair.usedTask = !pair.usedTask;
            }
        });
        for (const auto& pair : pairs) { const auto snapshot = state(pair); actual.insert(actual.end(), snapshot.begin(), snapshot.end()); }
        actual.push_back(static_cast<U>(events.size())); actual.insert(actual.end(), events.begin(), events.end());
        if (actual != wanted) {
            if (failures++ < 15) {
                std::cerr << "query case " << cases << " size " << actual.size() << "/" << wanted.size();
                for (std::size_t i = 0; i < actual.size() && i < wanted.size(); ++i) {
                    if (actual[i] != wanted[i]) { std::cerr << " field " << i << " core=" << std::hex << actual[i] << " exe=" << wanted[i] << std::dec; break; }
                }
                std::cerr << '\n';
            }
        }
        ++cases;
    }
    std::cout << "attractor queries: " << cases << " scenarios, " << failures << " differences\n";
    return failures || cases != 512 ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--queries") { return QueryFixture(argv[2]); }
    if (Behaviour() != 0) {
        return 1;
    }
    if (argc < 2) {
        std::cout << "ped_attractors_comparison: no fixture (SA_POPULATION_EXE unset), skipped\n";
        return 0;
    }
    Reader r;
    r.in.open(argv[1]);
    if (!r.in) {
        std::cerr << "cannot open " << argv[1] << '\n';
        return 1;
    }
    int gCases = 0, bCases = 0, pCases = 0, failures = 0, made = 0, placed = 0;
    std::string line;
    while (r.Next(line)) {
        if (line.empty()) continue;
        std::istringstream row(line);
        std::string tag;
        row >> tag;
        if (tag == "G") {
            ++gCases;
            std::uint32_t seed, centre[3], dist[4];
            int decision, num, area, hour, police, copModel, copType, count;
            row >> seed;
            for (auto& v : centre) row >> v;
            for (auto& v : dist) row >> v;
            row >> decision >> num >> area >> hour >> police >> copModel >> copType;
            std::vector<int> visible, occupations, adds;
            row >> count;
            visible.resize(static_cast<std::size_t>(count));
            for (auto& v : visible) row >> v;
            row >> count;
            occupations.resize(static_cast<std::size_t>(count));
            for (auto& v : occupations) row >> v;
            row >> count;
            adds.resize(static_cast<std::size_t>(count));
            for (auto& v : adds) row >> v;
            int entityCount;
            row >> entityCount;
            std::vector<std::vector<sa::PedAttractorEffect>> effects(static_cast<std::size_t>(entityCount));
            std::vector<std::vector<int>> empties(static_cast<std::size_t>(entityCount));
            std::vector<sa::AttractorEntity> entities(static_cast<std::size_t>(entityCount));
            for (int e = 0; e < entityCount; ++e) {
                r.Next(line);
                std::istringstream er(line);
                er >> tag;
                sa::AttractorEntity& entity = entities[static_cast<std::size_t>(e)];
                entity.matrix = ReadMatrix(er);
                int rw, entityArea, object, enable, n;
                er >> rw >> entityArea >> object >> enable >> n;
                entity.key = e;
                entity.hasRwObject = rw != 0;
                entity.areaCode = static_cast<std::uint8_t>(entityArea);
                entity.isObject = object != 0;
                entity.enableDisabledAttractors = (enable & 1) != 0;
                for (int k = 0; k < n; ++k) {
                    r.Next(line);
                    int empty = 0;
                    effects[static_cast<std::size_t>(e)].push_back(ReadEffect(line, empty));
                    empties[static_cast<std::size_t>(e)].push_back(empty);
                }
            }
            for (int e = 0; e < entityCount; ++e) {
                entities[static_cast<std::size_t>(e)].effects = effects[static_cast<std::size_t>(e)];
            }
            std::string result;
            const std::vector<std::string> expected = Events(r, result);
            std::vector<std::string> actual;
            std::size_t vi = 0, oi = 0, ai = 0;
            sa::GenerateAtAttractorsSteps steps;
            steps.findEntities = [&](const sa::Vector3& c, float radius, std::vector<sa::AttractorEntity>& out) {
                actual.push_back("F " + Bits(c) + ' ' + S(B(radius)) + " 0 512 1 0 0 1 0");
                out = entities;
            };
            steps.hasEmptySlot = [&](const sa::AttractorEntity& entity, std::int32_t effect) {
                actual.push_back("E " + S(entity.key) + ' ' + S(effect));
                return empties[static_cast<std::size_t>(entity.key)][static_cast<std::size_t>(effect)] != 0;
            };
            steps.isSphereVisible = [&](const sa::Vector3& p, float radius) {
                actual.push_back("V " + Bits(p) + ' ' + S(B(radius)));
                return visible[vi++ % visible.size()] != 0;
            };
            steps.chooseCivilianOccupation = [&](std::string_view script) {
                actual.push_back("O 0 0 4294967295 4294967295 4294967295 1 1 1 " +
                                 (script.empty() ? std::string("-") : std::string(script)));
                return occupations[oi++ % occupations.size()];
            };
            steps.defaultCopModel = [&] { return copModel; };
            steps.pedType = [&](std::int32_t model) { return model == copModel ? copType : 0; };
            steps.addPedAtAttractor = [&](std::int32_t model, const sa::AttractorEntity& entity, std::int32_t effect,
                                          const sa::Vector3& p, std::int32_t dm) {
                actual.push_back("A " + S(model) + ' ' + S(entity.key) + ' ' + S(effect) + ' ' + Bits(p) + ' ' + U(dm));
                return adds[ai++ % adds.size()] != 0;
            };
            sa::GenerateAtAttractorsInputs in;
            in.centre = V(centre);
            in.minDist = F(dist[0]);
            in.maxDist = F(dist[1]);
            in.minDistOffscreen = F(dist[2]);
            in.maxDistOffscreen = F(dist[3]);
            in.decisionMaker = decision;
            in.numPeds = num;
            in.currArea = static_cast<std::uint8_t>(area);
            in.hour = static_cast<std::uint8_t>(hour);
            in.inPoliceStation = police != 0;
            sa::CrtRandom random(seed);
            const std::int32_t got = sa::GeneratePedsAtAttractors(in, steps, random);
            made += got;
            const std::string mine = "R " + U(got) + ' ' + S(random.State());
            if (actual != expected || mine != result) {
                if (++failures <= 8) {
                    std::cerr << "G case " << gCases << " seed " << seed << " differs\n exe:\n" << Join(expected) << "  "
                              << result << "\n port:\n" << Join(actual) << "  " << mine << '\n';
                }
            }
        } else if (tag == "B") {
            ++bCases;
            const sa::Matrix matrix = ReadMatrix(row);
            std::uint32_t at[3], ground;
            int model, pedType, decision, queue, addOk, groundFound, n;
            for (auto& v : at) row >> v;
            row >> model >> pedType >> decision >> queue >> addOk >> groundFound >> ground >> n;
            std::vector<sa::Vector3> peds;
            for (int i = 0; i < n; ++i) {
                int used;
                std::uint32_t p[3];
                row >> used >> p[0] >> p[1] >> p[2];
                if (used) peds.push_back(V(p));
            }
            r.Next(line);
            int empty = 0;
            const sa::PedAttractorEffect fx = ReadEffect(line, empty);
            std::string result;
            const std::vector<std::string> expected = Events(r, result);
            std::vector<std::string> actual;
            sa::AddPedAtAttractorSteps steps;
            steps.queueTailArrived = [&] {
                actual.push_back("Q");
                return queue != 0;
            };
            steps.addPed = [&](std::int32_t type, std::int32_t m, const sa::Vector3& p) {
                actual.push_back("D " + S(type) + ' ' + S(m) + ' ' + Bits(p) + " 0");
                return addOk != 0;
            };
            steps.findZCoorForPed = [&](sa::Vector3& p) {
                actual.push_back("Z " + Bits(p));
                if (groundFound) p.z = F(ground);
            };
            const auto got = sa::AddPedAtAttractor(model, pedType, fx, matrix, V(at), peds, decision, steps);
            std::string mine = "R 0 0 0 0 0 0";
            if (got) {
                ++placed;
                // SetPedDecisionMakerType comes after AddPed and before PlacePedAtEffect's FindZ.
                const auto z = std::find_if(actual.begin(), actual.end(), [](const std::string& s) { return s[0] == 'Z'; });
                actual.insert(z, "K " + U(got->decisionMakerType));
                mine = "R 1 " + Bits(got->position) + ' ' + S(B(got->heading)) + ' ' + S(B(got->heading));
            }
            if (actual != expected || mine != result) {
                if (++failures <= 8) {
                    std::cerr << "B case " << bCases << " differs\n exe:\n" << Join(expected) << "  " << result
                              << "\n port:\n" << Join(actual) << "  " << mine << '\n';
                }
            }
        } else if (tag == "P") {
            ++pCases;
            int model, pedType, expected;
            std::string hex;
            row >> model >> pedType >> hex >> expected;
            sa::PedAttractorEffect fx;
            fx.script = Script(hex);
            const bool got = sa::PedMICanBeCreatedAtThisAttractor(model, pedType, fx.Script());
            if ((got ? 1 : 0) != expected) {
                if (++failures <= 8) {
                    std::cerr << "P model " << model << " type " << pedType << " script " << hex << ": exe "
                              << expected << " port " << got << '\n';
                }
            }
        }
    }
    std::cout << "ped_attractors_comparison: " << gCases << " GeneratePedsAtAttractors cases (" << made
              << " peds), " << bCases << " AddPedAtAttractor cases (" << placed << " placed), " << pCases
              << " PedMICanBeCreatedAtThisAttractor cases, " << failures << " differ\n";
    return failures == 0 && gCases > 0 && bCases > 0 && pCases > 0 ? 0 : 1;
}
